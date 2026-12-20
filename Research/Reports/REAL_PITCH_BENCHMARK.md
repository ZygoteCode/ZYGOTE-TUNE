# Benchmark del pitch su registrazioni reali (generato)

Generato il 2026-12-20 da `Research/Python/run_real_pitch_benchmark.py` (analizzatore `Research/Tools/zygote_tune_render.exe --analyze`, SHA-256 `33ced62a27db453f...`, copia della build release). Ogni numero di questo documento proviene da quella esecuzione; nessun valore è stimato a mano.

## 1. Dati e licenze

| dataset | fonte | licenza | contenuto | file valutati | durata valutata | SHA-256 archivio |
|---|---|---|---|---|---|---|
| vocadito | https://zenodo.org/records/5578807 (vocadito.zip) | CC BY 4.0 | 40 brani di canto solista, 7 lingue, F0 a frame (Tony/pYIN corretto a mano), 44.1 kHz | 40 | 13.6 min | `e0d6b99d3f9c594a...` |
| ptdb | https://www2.spsc.tugraz.at/databases/PTDB-TUG/ (SPEECH_DATA_ZIPPED.zip + DOCUMENTATION) | ODbL 1.0 (database) + DbCL 1.0 (contenuti) | 20 parlanti inglesi (10 F, 10 M), frasi TIMIT, 48 kHz; riferimento RAPT sul laringografo, passo 10 ms | 4718 | 576.2 min | `52a317069f114db2...` |
| vocalset | https://zenodo.org/records/1442513 (VocalSet11.zip, archivio v1.1) | CC BY 4.0 | 20 cantanti professionisti (9 F, 11 M), 17 tecniche, nessuna annotazione F0 | 827 | 144.8 min | `df3dbe37b3dd840d...` |

I file scaricati sono trattati come dati non fidati: nessun contenuto viene eseguito, gli script stanno fuori dalle cartelle dei dataset e Python gira in modalità isolata (`-I`). Download e verifica: `scripts/fetch_datasets.ps1`.

## 2. Metodo

**Sistemi confrontati** (stessi file, stessi frame di valutazione):

- **ZVIA** (Multi-Estimator Pitch Consensus) tramite `zygote_tune_render --analyze`, con ritardo di decodifica
  (lookahead del Viterbi a ritardo fisso) di **0** (causale, latenza minima), **4** (10 ms) e **16** frame (40 ms),
  nel range di ricerca "di profilo" del file; e con il range **wide 65-1200 Hz** (profilo predefinito del plug-in
  "Wide (Any Voice)"), ritardo 0 e 4 (anche 16 su vocadito).
- **E1 / E2 / E3**: la preferenza di ciascuno stimatore interno (regola del primo minimo YIN, picco NCCF,
  evidenza spettrale armoniche-meno-interarmoniche) letta dagli stessi frame di ZVIA lag 0, con la decisione di
  voicing di ZVIA (come nel benchmark sintetico).
- **YIN** e **ACF** di riferimento di `zt/baselines.py`, nello stesso range di profilo. Per reggere ore di audio si
  usa la copia vettorizzata `realbench/fastbase.py` (r(tau) per FFT a blocchi, il resto identico); il controllo
  `--stage check` su audio reale (vocadito_1 e F01_sa1, 1581 frame) dà il 100 % di frame identici (voicing uguale e
  F0 entro 0.01 cent) rispetto all'implementazione originale.

**Range di ricerca per file**: vocadito 60-1100 Hz (canto); PTDB-TUG 60-400 Hz per i parlanti maschi e 100-600 Hz
per le parlanti femmine (dal nome del parlante, come farebbe un utente che sceglie il profilo); VocalSet 60-1100 Hz.

**Riferimenti**:

- vocadito: `Annotations/F0/vocadito_<n>_f0.csv`, colonne tempo (s) e F0 (Hz), passo uniforme 256/44100 s
  (5.8 ms) a partire da 0, 0 = nessuna F0; annotazione Tony (pYIN corretto a mano da un annotatore).
- PTDB-TUG: `REF/<parlante>/ref_<parlante>_<frase>.f0`, quattro colonne per frame da 10 ms (uscita RAPT sul
  segnale del laringografo: F0, decisione di voicing, RMS, picco di correlazione normalizzata). Un frame è voiced se
  F0 > 0 e voicing > 0.5; il frame i è posto a i x 10 ms + offset, con l'offset **misurato** (sezione seguente) invece
  che presunto. Due frasi della parlante F08 (si1912, si1913) mancano dall'archivio (né microfono né riferimento;
  errore segnalato in `SPEAKER-PROFILES.txt`): 4718 registrazioni valutabili su 4720.
- VocalSet non ha annotazioni F0: solo statistiche senza riferimento (sezione 5).

**Ricampionamento senza inventare voicing**: il riferimento viene portato su una griglia di 0.5 ms; un istante è
voiced solo se il frame annotato più vicino lo è, la F0 è interpolata in cent solo tra due frame annotati entrambi
voiced (altrimenti si usa il valore più vicino); fuori dallo span annotato è unvoiced. Ogni sistema è valutato ai
propri istanti (`time_s` dell'analizzatore è il centro dello span effettivamente analizzato; per YIN/ACF il centro
della finestra).

**Metriche** (definizioni di `zt/metrics.py`, importato senza modifiche; `pitch_metrics` viene chiamato per ogni
file, e gli stessi conteggi vengono sommati su tutti i frame di un dataset o di un gruppo):

- **RPA**: frazione dei frame voiced del riferimento in cui il sistema dichiara voiced **e** sta entro 50 cent
  (un frame mancato conta come errore, come mir_eval con stime unvoiced prive di pitch); **RCA** idem a meno
  dell'ottava.
- **VR** (voicing recall) e **VFA** (falsi allarmi sui frame unvoiced del riferimento); **VDE** errore di
  decisione voiced/unvoiced su tutti i frame; **OA** accuratezza complessiva (pitch corretto sui voiced + rifiuto
  corretto sugli unvoiced).
- **GPE** (errore > 20 %) e **errori d'ottava** (|errore| = 1200 o 2400 cent +/- 150) sui frame voiced per
  entrambi; **mediana |err|** sugli stessi frame (istogramma a 0.25 cent).
- **RPA voicing-oracolo**: per i sistemi che forniscono un candidato anche quando dichiarano unvoiced (ZVIA,
  colonna `cents`; YIN/ACF sempre), accuratezza del miglior candidato su tutti i frame voiced del riferimento.
  Separa gli errori di voicing da quelli di pitch.
- **ECE**: calibrazione della confidenza di ZVIA (5 classi; corretto = entro 50 cent), sui frame voiced per entrambi.

Convenzione principale: **tutti i frame** (esclusi solo i primi e gli ultimi 50 ms di ogni file, dove le finestre
sono incomplete per tutti i sistemi). Per confronto con il benchmark sintetico si riporta anche la variante che
esclude i frame entro 30 ms da un bordo di voicing del riferimento, che però nasconde proprio attacchi e rilasci.
Le cifre sono aggregate per frame sull'intero dataset (non medie di file).

**VocalSet**: sottoinsieme rappresentativo = per ogni cantante e tecnica, le prese sulla vocale "a" degli
esercizi (scale, arpeggi, note lunghe) più tutti gli estratti cantati/parlati; ZVIA lag 0 e 4 e YIN di riferimento
nel range 60-1100 Hz.


Allineamento temporale del riferimento, vocadito (40 file): RPA aggregata al variare dello spostamento dell'asse dei tempi del riferimento (ZVIA lag 0 / YIN rif. / NCCF). Offset scelto: **+5.0 ms**.

| spostamento | -0.0300 | -0.0275 | -0.0250 | -0.0225 | -0.0200 | -0.0175 | -0.0150 | -0.0125 | -0.0100 | -0.0075 | -0.0050 | -0.0025 | -0.0000 | +0.0025 | +0.0050 | +0.0075 | +0.0100 | +0.0125 | +0.0150 | +0.0175 | +0.0200 | +0.0225 | +0.0250 | +0.0275 | +0.0300 | +0.0325 | +0.0350 | +0.0375 | +0.0400 | +0.0425 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| ZVIA lag 0 | 0.735 | 0.754 | 0.774 | 0.796 | 0.818 | 0.842 | 0.865 | 0.889 | 0.913 | 0.935 | 0.953 | 0.966 | 0.974 | 0.978 | 0.979 | 0.975 | 0.964 | 0.947 | 0.926 | 0.903 | 0.880 | 0.856 | 0.833 | 0.811 | 0.790 | 0.770 | 0.751 | 0.734 | 0.717 | 0.701 |
| YIN (ref.) | 0.663 | 0.679 | 0.696 | 0.714 | 0.733 | 0.753 | 0.774 | 0.795 | 0.816 | 0.837 | 0.857 | 0.875 | 0.888 | 0.896 | 0.899 | 0.901 | 0.902 | 0.902 | 0.898 | 0.890 | 0.876 | 0.858 | 0.838 | 0.817 | 0.795 | 0.774 | 0.754 | 0.734 | 0.716 | 0.698 |
| E2 NCCF | 0.718 | 0.737 | 0.756 | 0.777 | 0.799 | 0.822 | 0.846 | 0.869 | 0.892 | 0.914 | 0.932 | 0.944 | 0.952 | 0.957 | 0.957 | 0.952 | 0.942 | 0.925 | 0.905 | 0.882 | 0.859 | 0.836 | 0.813 | 0.792 | 0.771 | 0.752 | 0.734 | 0.716 | 0.700 | 0.685 |

Allineamento temporale del riferimento, ptdb (429 file): RPA aggregata al variare dello spostamento dell'asse dei tempi del riferimento (ZVIA lag 0 / YIN rif. / NCCF). Offset scelto: **+22.5 ms**.

| spostamento | -0.0300 | -0.0275 | -0.0250 | -0.0225 | -0.0200 | -0.0175 | -0.0150 | -0.0125 | -0.0100 | -0.0075 | -0.0050 | -0.0025 | -0.0000 | +0.0025 | +0.0050 | +0.0075 | +0.0100 | +0.0125 | +0.0150 | +0.0175 | +0.0200 | +0.0225 | +0.0250 | +0.0275 | +0.0300 | +0.0325 | +0.0350 | +0.0375 | +0.0400 | +0.0425 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| ZVIA lag 0 | 0.261 | 0.273 | 0.286 | 0.300 | 0.315 | 0.331 | 0.350 | 0.371 | 0.393 | 0.419 | 0.446 | 0.478 | 0.513 | 0.554 | 0.597 | 0.643 | 0.689 | 0.732 | 0.766 | 0.789 | 0.800 | 0.800 | 0.789 | 0.767 | 0.734 | 0.693 | 0.648 | 0.604 | 0.561 | 0.522 |
| YIN (ref.) | 0.198 | 0.208 | 0.218 | 0.229 | 0.241 | 0.253 | 0.268 | 0.283 | 0.301 | 0.319 | 0.340 | 0.362 | 0.387 | 0.414 | 0.444 | 0.475 | 0.506 | 0.537 | 0.561 | 0.580 | 0.591 | 0.597 | 0.596 | 0.592 | 0.582 | 0.566 | 0.543 | 0.517 | 0.486 | 0.455 |
| E2 NCCF | 0.258 | 0.270 | 0.283 | 0.297 | 0.312 | 0.329 | 0.347 | 0.368 | 0.390 | 0.415 | 0.443 | 0.474 | 0.510 | 0.550 | 0.593 | 0.640 | 0.685 | 0.727 | 0.760 | 0.782 | 0.792 | 0.791 | 0.779 | 0.757 | 0.724 | 0.684 | 0.640 | 0.596 | 0.554 | 0.516 |

## 3. Risultati per dataset

### vocadito (canto)

Tutti i frame (esclusi solo i primi/ultimi 50 ms), offset del riferimento +5.0 ms:

| sistema | RPA | RCA | VR | VFA | GPE (>20 %) | errori d'ottava | VDE | OA | RPA voicing-oracolo | mediana \|err\| (cent) | ECE |
|---|---|---|---|---|---|---|---|---|---|---|---|
| ZVIA lag 0 | 0.979 | 0.986 | 0.996 | 0.252 | 0.011 | 0.007 | 0.088 | 0.901 | 0.982 | 2.24 | 0.018 |
| ZVIA lag 4 | 0.979 | 0.986 | 0.996 | 0.252 | 0.011 | 0.007 | 0.088 | 0.901 | 0.982 | 2.24 | 0.018 |
| ZVIA lag 16 | 0.979 | 0.986 | 0.996 | 0.253 | 0.011 | 0.007 | 0.088 | 0.901 | 0.982 | 2.24 | 0.018 |
| ZVIA wide lag 0 | 0.978 | 0.985 | 0.996 | 0.253 | 0.011 | 0.007 | 0.088 | 0.900 | 0.981 | 2.37 | 0.017 |
| ZVIA wide lag 4 | 0.978 | 0.984 | 0.996 | 0.253 | 0.011 | 0.007 | 0.088 | 0.900 | 0.981 | 2.37 | 0.017 |
| ZVIA wide lag 16 | 0.978 | 0.984 | 0.996 | 0.253 | 0.011 | 0.007 | 0.088 | 0.900 | 0.981 | 2.37 | 0.017 |
| E1 YIN rule | 0.963 | 0.982 | 0.996 | 0.252 | 0.026 | 0.021 | 0.088 | 0.890 | 0.965 | 2.30 | - |
| E2 NCCF | 0.957 | 0.985 | 0.996 | 0.250 | 0.033 | 0.029 | 0.087 | 0.887 | 0.959 | 2.31 | - |
| E3 spectral | 0.970 | 0.976 | 0.996 | 0.252 | 0.020 | 0.007 | 0.088 | 0.895 | 0.972 | 2.27 | - |
| YIN (ref.) | 0.899 | 0.912 | 0.918 | 0.076 | 0.017 | 0.014 | 0.080 | 0.908 | 0.963 | 2.45 | - |
| ACF (ref.) | 0.855 | 0.959 | 0.998 | 0.514 | 0.134 | 0.105 | 0.174 | 0.731 | 0.856 | 4.42 | - |

Stessa tabella escludendo i frame entro 30 ms da un bordo di voicing del riferimento (convenzione del benchmark sintetico):

| sistema | RPA | RCA | VR | VFA | GPE (>20 %) | errori d'ottava | VDE | OA | RPA voicing-oracolo | mediana \|err\| (cent) | ECE |
|---|---|---|---|---|---|---|---|---|---|---|---|
| ZVIA lag 0 | 0.989 | 0.994 | 1.000 | 0.164 | 0.009 | 0.005 | 0.051 | 0.942 | 0.989 | 2.24 | 0.018 |
| ZVIA lag 4 | 0.989 | 0.994 | 1.000 | 0.164 | 0.009 | 0.005 | 0.051 | 0.942 | 0.989 | 2.24 | 0.018 |
| ZVIA lag 16 | 0.989 | 0.994 | 1.000 | 0.165 | 0.009 | 0.005 | 0.051 | 0.942 | 0.989 | 2.24 | 0.018 |
| ZVIA wide lag 0 | 0.988 | 0.993 | 0.999 | 0.165 | 0.009 | 0.005 | 0.051 | 0.941 | 0.989 | 2.37 | 0.017 |
| ZVIA wide lag 4 | 0.988 | 0.993 | 0.999 | 0.165 | 0.009 | 0.005 | 0.051 | 0.941 | 0.989 | 2.37 | 0.017 |
| ZVIA wide lag 16 | 0.989 | 0.993 | 0.999 | 0.165 | 0.009 | 0.005 | 0.051 | 0.941 | 0.989 | 2.37 | 0.017 |
| E1 YIN rule | 0.974 | 0.991 | 1.000 | 0.164 | 0.022 | 0.017 | 0.051 | 0.931 | 0.974 | 2.30 | - |
| E2 NCCF | 0.969 | 0.994 | 1.000 | 0.162 | 0.029 | 0.025 | 0.050 | 0.929 | 0.969 | 2.31 | - |
| E3 spectral | 0.980 | 0.984 | 1.000 | 0.164 | 0.018 | 0.005 | 0.051 | 0.935 | 0.980 | 2.27 | - |
| YIN (ref.) | 0.944 | 0.956 | 0.962 | 0.046 | 0.016 | 0.013 | 0.041 | 0.947 | 0.976 | 2.45 | - |
| ACF (ref.) | 0.859 | 0.967 | 1.000 | 0.450 | 0.138 | 0.108 | 0.139 | 0.764 | 0.859 | 4.42 | - |

Per gruppo (register; valori RPA / VR / VFA / tasso d'ottava):

| register | file | frame voiced (rif.) | ZVIA lag 0 RPA / VR / VFA / ottava | ZVIA lag 4 RPA / VR / VFA / ottava | ZVIA wide lag 0 RPA / VR / VFA / ottava | YIN (ref.) RPA / VR / VFA / ottava | ACF (ref.) RPA / VR / VFA / ottava |
|---|---|---|---|---|---|---|---|
| high (avg >= G3) | 26 | 143264 | 0.979 / 0.996 / 0.273 / 0.010 | 0.979 / 0.996 / 0.273 / 0.010 | 0.978 / 0.996 / 0.273 / 0.010 | 0.915 / 0.935 / 0.095 / 0.017 | 0.828 / 0.998 / 0.490 / 0.121 |
| low (avg < G3) | 14 | 72980 | 0.978 / 0.995 / 0.216 / 0.002 | 0.978 / 0.995 / 0.216 / 0.002 | 0.976 / 0.995 / 0.217 / 0.002 | 0.869 / 0.883 / 0.044 / 0.006 | 0.908 / 0.998 / 0.554 / 0.075 |

### PTDB-TUG (parlato, microfono)

Tutti i frame (esclusi solo i primi/ultimi 50 ms), offset del riferimento +22.5 ms:

| sistema | RPA | RCA | VR | VFA | GPE (>20 %) | errori d'ottava | VDE | OA | RPA voicing-oracolo | mediana \|err\| (cent) | ECE |
|---|---|---|---|---|---|---|---|---|---|---|---|
| ZVIA lag 0 | 0.798 | 0.810 | 0.908 | 0.057 | 0.027 | 0.018 | 0.065 | 0.909 | 0.819 | 10.68 | 0.044 |
| ZVIA lag 4 | 0.798 | 0.810 | 0.908 | 0.057 | 0.027 | 0.018 | 0.065 | 0.909 | 0.819 | 10.68 | 0.044 |
| ZVIA lag 16 | 0.798 | 0.810 | 0.908 | 0.057 | 0.027 | 0.018 | 0.065 | 0.909 | 0.819 | 10.68 | 0.044 |
| ZVIA wide lag 0 | 0.813 | 0.827 | 0.917 | 0.064 | 0.028 | 0.019 | 0.068 | 0.907 | 0.830 | 10.29 | 0.036 |
| ZVIA wide lag 4 | 0.813 | 0.827 | 0.917 | 0.064 | 0.027 | 0.018 | 0.068 | 0.907 | 0.831 | 10.28 | 0.037 |
| E1 YIN rule | 0.790 | 0.808 | 0.908 | 0.057 | 0.036 | 0.026 | 0.065 | 0.907 | 0.807 | 10.82 | - |
| E2 NCCF | 0.788 | 0.807 | 0.907 | 0.057 | 0.038 | 0.028 | 0.065 | 0.906 | 0.806 | 10.84 | - |
| E3 spectral | 0.794 | 0.805 | 0.908 | 0.057 | 0.032 | 0.018 | 0.065 | 0.908 | 0.814 | 10.77 | - |
| YIN (ref.) | 0.600 | 0.607 | 0.626 | 0.012 | 0.016 | 0.014 | 0.098 | 0.896 | 0.804 | 7.95 | - |
| ACF (ref.) | 0.780 | 0.816 | 0.937 | 0.363 | 0.061 | 0.046 | 0.292 | 0.671 | 0.791 | 12.39 | - |

Stessa tabella escludendo i frame entro 30 ms da un bordo di voicing del riferimento (convenzione del benchmark sintetico):

| sistema | RPA | RCA | VR | VFA | GPE (>20 %) | errori d'ottava | VDE | OA | RPA voicing-oracolo | mediana \|err\| (cent) | ECE |
|---|---|---|---|---|---|---|---|---|---|---|---|
| ZVIA lag 0 | 0.881 | 0.892 | 0.949 | 0.035 | 0.021 | 0.015 | 0.038 | 0.949 | 0.891 | 10.68 | 0.044 |
| ZVIA lag 4 | 0.881 | 0.892 | 0.949 | 0.035 | 0.021 | 0.015 | 0.038 | 0.949 | 0.891 | 10.68 | 0.044 |
| ZVIA lag 16 | 0.881 | 0.892 | 0.949 | 0.035 | 0.021 | 0.015 | 0.038 | 0.949 | 0.891 | 10.68 | 0.044 |
| ZVIA wide lag 0 | 0.893 | 0.904 | 0.957 | 0.039 | 0.020 | 0.014 | 0.040 | 0.948 | 0.901 | 10.29 | 0.036 |
| ZVIA wide lag 4 | 0.893 | 0.904 | 0.957 | 0.039 | 0.020 | 0.014 | 0.040 | 0.948 | 0.902 | 10.28 | 0.037 |
| E1 YIN rule | 0.875 | 0.889 | 0.949 | 0.035 | 0.026 | 0.020 | 0.038 | 0.948 | 0.884 | 10.82 | - |
| E2 NCCF | 0.874 | 0.890 | 0.949 | 0.035 | 0.029 | 0.022 | 0.038 | 0.948 | 0.883 | 10.84 | - |
| E3 spectral | 0.876 | 0.886 | 0.949 | 0.035 | 0.026 | 0.015 | 0.038 | 0.948 | 0.886 | 10.77 | - |
| YIN (ref.) | 0.715 | 0.722 | 0.737 | 0.008 | 0.013 | 0.011 | 0.058 | 0.938 | 0.883 | 7.95 | - |
| ACF (ref.) | 0.861 | 0.894 | 0.963 | 0.358 | 0.050 | 0.041 | 0.295 | 0.685 | 0.866 | 12.39 | - |

Per gruppo (gender; valori RPA / VR / VFA / tasso d'ottava):

| gender | file | frame voiced (rif.) | ZVIA lag 0 RPA / VR / VFA / ottava | ZVIA lag 4 RPA / VR / VFA / ottava | ZVIA wide lag 0 RPA / VR / VFA / ottava | YIN (ref.) RPA / VR / VFA / ottava | ACF (ref.) RPA / VR / VFA / ottava |
|---|---|---|---|---|---|---|---|
| female | 2358 | 1611645 | 0.804 / 0.930 / 0.075 / 0.033 | 0.804 / 0.930 / 0.075 / 0.033 | 0.842 / 0.949 / 0.079 / 0.034 | 0.714 / 0.755 / 0.022 / 0.021 | 0.778 / 0.947 / 0.399 / 0.071 |
| male | 2360 | 1615783 | 0.792 / 0.885 / 0.039 / 0.003 | 0.793 / 0.885 / 0.039 / 0.003 | 0.783 / 0.886 / 0.047 / 0.002 | 0.486 / 0.498 / 0.003 / 0.003 | 0.782 / 0.927 / 0.327 / 0.021 |

Per parlante (RPA / VR / VFA / tasso d'ottava; controllo del riferimento nella tabella successiva):

| speaker | file | frame voiced (rif.) | ZVIA lag 0 RPA / VR / VFA / ottava | ZVIA lag 4 RPA / VR / VFA / ottava | ZVIA wide lag 0 RPA / VR / VFA / ottava | YIN (ref.) RPA / VR / VFA / ottava | ACF (ref.) RPA / VR / VFA / ottava |
|---|---|---|---|---|---|---|---|
| F01 | 236 | 154188 | 0.820 / 0.948 / 0.068 / 0.021 | 0.820 / 0.948 / 0.068 / 0.021 | 0.856 / 0.963 / 0.070 / 0.024 | 0.715 / 0.750 / 0.025 / 0.008 | 0.809 / 0.958 / 0.407 / 0.041 |
| F02 | 236 | 128119 | 0.916 / 0.986 / 0.104 / 0.004 | 0.916 / 0.986 / 0.104 / 0.004 | 0.933 / 0.992 / 0.109 / 0.007 | 0.853 / 0.881 / 0.036 / 0.005 | 0.883 / 0.991 / 0.402 / 0.045 |
| F03 | 236 | 200796 | 0.856 / 0.965 / 0.086 / 0.019 | 0.856 / 0.965 / 0.086 / 0.019 | 0.884 / 0.976 / 0.091 / 0.022 | 0.777 / 0.815 / 0.016 / 0.014 | 0.825 / 0.978 / 0.405 / 0.059 |
| F04 | 236 | 160918 | 0.758 / 0.884 / 0.105 / 0.017 | 0.758 / 0.884 / 0.105 / 0.017 | 0.783 / 0.893 / 0.108 / 0.019 | 0.651 / 0.696 / 0.045 / 0.015 | 0.753 / 0.911 / 0.440 / 0.031 |
| F05 | 236 | 195812 | 0.813 / 0.928 / 0.062 / 0.013 | 0.814 / 0.928 / 0.062 / 0.013 | 0.825 / 0.935 / 0.062 / 0.035 | 0.666 / 0.701 / 0.011 / 0.022 | 0.771 / 0.947 / 0.392 / 0.074 |
| F06 | 236 | 185093 | 0.723 / 0.923 / 0.052 / 0.103 | 0.723 / 0.923 / 0.052 / 0.103 | 0.812 / 0.954 / 0.056 / 0.061 | 0.646 / 0.702 / 0.010 / 0.047 | 0.702 / 0.942 / 0.418 / 0.140 |
| F07 | 236 | 138450 | 0.874 / 0.966 / 0.050 / 0.024 | 0.874 / 0.966 / 0.050 / 0.023 | 0.903 / 0.975 / 0.052 / 0.018 | 0.818 / 0.849 / 0.012 / 0.011 | 0.844 / 0.974 / 0.324 / 0.059 |
| F08 | 234 | 143527 | 0.681 / 0.846 / 0.070 / 0.057 | 0.681 / 0.846 / 0.070 / 0.057 | 0.711 / 0.859 / 0.074 / 0.056 | 0.615 / 0.694 / 0.026 / 0.050 | 0.669 / 0.887 / 0.411 / 0.085 |
| F09 | 236 | 183709 | 0.857 / 0.956 / 0.058 / 0.009 | 0.857 / 0.956 / 0.058 / 0.009 | 0.882 / 0.969 / 0.064 / 0.019 | 0.767 / 0.796 / 0.011 / 0.010 | 0.802 / 0.966 / 0.396 / 0.080 |
| F10 | 236 | 121033 | 0.734 / 0.886 / 0.078 / 0.075 | 0.734 / 0.886 / 0.078 / 0.075 | 0.840 / 0.971 / 0.094 / 0.087 | 0.639 / 0.677 / 0.021 / 0.037 | 0.727 / 0.903 / 0.382 / 0.088 |
| M01 | 236 | 157074 | 0.790 / 0.884 / 0.036 / 0.001 | 0.790 / 0.884 / 0.036 / 0.001 | 0.783 / 0.885 / 0.043 / 0.001 | 0.489 / 0.503 / 0.001 / 0.002 | 0.777 / 0.930 / 0.374 / 0.020 |
| M02 | 236 | 157354 | 0.662 / 0.776 / 0.038 / 0.003 | 0.662 / 0.776 / 0.038 / 0.002 | 0.655 / 0.778 / 0.046 / 0.002 | 0.332 / 0.342 / 0.004 / 0.002 | 0.663 / 0.845 / 0.321 / 0.016 |
| M03 | 236 | 190529 | 0.815 / 0.892 / 0.032 / 0.001 | 0.815 / 0.892 / 0.032 / 0.001 | 0.788 / 0.877 / 0.039 / 0.002 | 0.503 / 0.513 / 0.001 / 0.000 | 0.824 / 0.931 / 0.296 / 0.002 |
| M04 | 236 | 190216 | 0.823 / 0.907 / 0.038 / 0.002 | 0.823 / 0.907 / 0.038 / 0.001 | 0.813 / 0.909 / 0.054 / 0.001 | 0.570 / 0.578 / 0.001 / 0.002 | 0.822 / 0.948 / 0.316 / 0.014 |
| M05 | 236 | 182690 | 0.779 / 0.883 / 0.036 / 0.002 | 0.779 / 0.883 / 0.036 / 0.002 | 0.774 / 0.889 / 0.044 / 0.002 | 0.437 / 0.450 / 0.002 / 0.003 | 0.749 / 0.932 / 0.355 / 0.025 |
| M06 | 236 | 205991 | 0.860 / 0.931 / 0.056 / 0.003 | 0.860 / 0.931 / 0.056 / 0.003 | 0.854 / 0.930 / 0.066 / 0.002 | 0.561 / 0.571 / 0.004 / 0.007 | 0.837 / 0.954 / 0.242 / 0.036 |
| M07 | 236 | 147500 | 0.792 / 0.883 / 0.046 / 0.009 | 0.793 / 0.883 / 0.046 / 0.008 | 0.786 / 0.883 / 0.051 / 0.008 | 0.570 / 0.591 / 0.010 / 0.006 | 0.767 / 0.921 / 0.374 / 0.052 |
| M08 | 236 | 114541 | 0.749 / 0.877 / 0.037 / 0.000 | 0.749 / 0.877 / 0.037 / 0.000 | 0.740 / 0.882 / 0.045 / 0.000 | 0.382 / 0.390 / 0.001 / 0.000 | 0.752 / 0.922 / 0.288 / 0.003 |
| M09 | 236 | 124288 | 0.810 / 0.903 / 0.049 / 0.008 | 0.810 / 0.903 / 0.049 / 0.007 | 0.801 / 0.907 / 0.059 / 0.007 | 0.543 / 0.555 / 0.004 / 0.004 | 0.799 / 0.939 / 0.321 / 0.025 |
| M10 | 236 | 145600 | 0.808 / 0.895 / 0.023 / 0.001 | 0.808 / 0.895 / 0.023 / 0.001 | 0.800 / 0.904 / 0.028 / 0.001 | 0.426 / 0.433 / 0.001 / 0.000 | 0.799 / 0.934 / 0.379 / 0.012 |

Controllo del riferimento per parlante: frazione dei frame voiced del riferimento con F0 tra 99 e 101 Hz e frazione dei frame voiced del riferimento acusticamente silenziosi (microfono oltre 40 dB sotto il 95° percentile dei frame voiced del file):

| speaker | frame voiced (rif.) | F0 rif. 99-101 Hz | voiced ma silenziosi |
|---|---|---|---|
| F01 | 38624 | 0.000 | 0.001 |
| F02 | 32076 | 0.000 | 0.000 |
| F03 | 50338 | 0.004 | 0.001 |
| F04 | 40323 | 0.028 | 0.056 |
| F05 | 48986 | 0.003 | 0.004 |
| F06 | 46319 | 0.007 | 0.003 |
| F07 | 34707 | 0.002 | 0.000 |
| F08 | 35945 | 0.098 | 0.081 |
| F09 | 46016 | 0.003 | 0.001 |
| F10 | 30285 | 0.001 | 0.000 |
| M01 | 39276 | 0.047 | 0.006 |
| M02 | 39441 | 0.049 | 0.089 |
| M03 | 47524 | 0.028 | 0.000 |
| M04 | 47609 | 0.067 | 0.001 |
| M05 | 45638 | 0.017 | 0.004 |
| M06 | 51605 | 0.043 | 0.001 |
| M07 | 36864 | 0.052 | 0.065 |
| M08 | 28666 | 0.041 | 0.000 |
| M09 | 31096 | 0.069 | 0.002 |
| M10 | 36442 | 0.040 | 0.000 |

Variante **pulita**: senza la parlante F08 e senza i frame che il riferimento dichiara voiced mentre il microfono è a oltre 40 dB sotto il 95° percentile dei frame voiced del file (silenzio acustico: artefatti del riferimento):

| sistema | RPA | RCA | VR | VFA | GPE (>20 %) | errori d'ottava | VDE | OA | RPA voicing-oracolo | mediana \|err\| (cent) | ECE |
|---|---|---|---|---|---|---|---|---|---|---|---|
| ZVIA lag 0 | 0.813 | 0.824 | 0.921 | 0.056 | 0.024 | 0.017 | 0.062 | 0.913 | 0.834 | 10.59 | 0.040 |
| ZVIA lag 4 | 0.813 | 0.824 | 0.921 | 0.056 | 0.024 | 0.016 | 0.062 | 0.913 | 0.834 | 10.59 | 0.040 |
| ZVIA lag 16 | 0.813 | 0.824 | 0.921 | 0.056 | 0.024 | 0.016 | 0.062 | 0.913 | 0.834 | 10.59 | 0.040 |
| ZVIA wide lag 0 | 0.827 | 0.841 | 0.931 | 0.063 | 0.025 | 0.017 | 0.065 | 0.911 | 0.845 | 10.22 | 0.033 |
| ZVIA wide lag 4 | 0.828 | 0.841 | 0.931 | 0.063 | 0.024 | 0.016 | 0.065 | 0.911 | 0.846 | 10.21 | 0.034 |
| E1 YIN rule | 0.805 | 0.822 | 0.921 | 0.056 | 0.033 | 0.025 | 0.062 | 0.911 | 0.821 | 10.73 | - |
| E2 NCCF | 0.803 | 0.822 | 0.921 | 0.056 | 0.035 | 0.026 | 0.062 | 0.911 | 0.821 | 10.74 | - |
| E3 spectral | 0.809 | 0.819 | 0.921 | 0.056 | 0.029 | 0.016 | 0.062 | 0.912 | 0.829 | 10.68 | - |
| YIN (ref.) | 0.607 | 0.614 | 0.631 | 0.012 | 0.013 | 0.012 | 0.096 | 0.898 | 0.817 | 7.89 | - |
| ACF (ref.) | 0.794 | 0.829 | 0.947 | 0.361 | 0.056 | 0.044 | 0.288 | 0.676 | 0.805 | 12.33 | - |

## 4. Dove sbaglia ZVIA

### vocadito (canto)

Destino dei frame voiced del riferimento (frazioni) e falsi allarmi:

| sistema | corretti (<=50 c) | mancati (dichiarati unvoiced) | errore d'ottava | altro errore >50 c | falsi allarmi (su frame unvoiced) |
|---|---|---|---|---|---|
| ZVIA lag 0 | 0.979 | 0.004 | 0.007 | 0.010 | 0.252 |
| ZVIA lag 4 | 0.979 | 0.004 | 0.007 | 0.010 | 0.252 |
| ZVIA lag 16 | 0.979 | 0.004 | 0.007 | 0.010 | 0.253 |
| YIN (ref.) | 0.899 | 0.082 | 0.013 | 0.006 | 0.076 |
| ACF (ref.) | 0.855 | 0.002 | 0.105 | 0.038 | 0.514 |

Errori d'ottava di ZVIA lag 0: 415 verso l'alto (armonica), 1193 verso il basso (subarmonica).

Per F0 del riferimento (frazioni corretti / mancati / ottava / altro):

| intervallo | frame (rif. voiced) | ZVIA lag 0 corretti / mancati / ottava / altro | ZVIA lag 4 corretti / mancati / ottava / altro | YIN (ref.) corretti / mancati / ottava / altro |
|---|---|---|---|---|
| < 100 Hz | 2996 | 0.978 / 0.007 / 0.000 / 0.015 | 0.978 / 0.007 / 0.000 / 0.015 | 0.596 / 0.402 / 0.000 / 0.002 |
| 100-150 | 43584 | 0.986 / 0.005 / 0.001 / 0.008 | 0.986 / 0.005 / 0.001 / 0.008 | 0.873 / 0.120 / 0.003 / 0.003 |
| 150-200 | 43106 | 0.963 / 0.004 / 0.014 / 0.019 | 0.962 / 0.004 / 0.014 / 0.019 | 0.873 / 0.095 / 0.020 / 0.012 |
| 200-300 | 93028 | 0.981 / 0.004 / 0.007 / 0.008 | 0.982 / 0.004 / 0.006 / 0.008 | 0.922 / 0.063 / 0.010 / 0.005 |
| 300-450 | 33442 | 0.982 / 0.002 / 0.011 / 0.004 | 0.983 / 0.002 / 0.011 / 0.004 | 0.931 / 0.043 / 0.024 / 0.003 |
| 450-700 | 119 | 1.000 / 0.000 / 0.000 / 0.000 | 1.000 / 0.000 / 0.000 / 0.000 | 0.933 / 0.067 / 0.000 / 0.000 |
| >= 700 | 0 | - | - | - |

Per distanza dall'attacco del segmento voiced del riferimento:

| intervallo | frame (rif. voiced) | ZVIA lag 0 corretti / mancati / ottava / altro | ZVIA lag 4 corretti / mancati / ottava / altro | YIN (ref.) corretti / mancati / ottava / altro |
|---|---|---|---|---|
| 0-30 ms | 14113 | 0.924 / 0.033 / 0.027 / 0.015 | 0.930 / 0.033 / 0.022 / 0.015 | 0.480 / 0.495 / 0.018 / 0.007 |
| 30-60 ms | 13905 | 0.976 / 0.001 / 0.013 / 0.010 | 0.977 / 0.001 / 0.012 / 0.010 | 0.901 / 0.080 / 0.013 / 0.005 |
| 60-100 ms | 17616 | 0.984 / 0.001 / 0.007 / 0.008 | 0.984 / 0.001 / 0.007 / 0.008 | 0.921 / 0.062 / 0.012 / 0.005 |
| 100-200 ms | 38270 | 0.983 / 0.002 / 0.006 / 0.008 | 0.983 / 0.002 / 0.007 / 0.008 | 0.931 / 0.052 / 0.013 / 0.005 |
| >= 200 ms | 132428 | 0.983 / 0.002 / 0.005 / 0.010 | 0.982 / 0.002 / 0.005 / 0.010 | 0.932 / 0.050 / 0.012 / 0.006 |

Per distanza dalla fine del segmento voiced (rilascio):

| intervallo | frame (rif. voiced) | ZVIA lag 0 corretti / mancati / ottava / altro | ZVIA lag 4 corretti / mancati / ottava / altro | YIN (ref.) corretti / mancati / ottava / altro |
|---|---|---|---|---|
| 0-30 ms | 14015 | 0.897 / 0.022 / 0.018 / 0.063 | 0.892 / 0.022 / 0.022 / 0.064 | 0.715 / 0.266 / 0.013 / 0.006 |
| 30-60 ms | 13863 | 0.981 / 0.003 / 0.008 / 0.008 | 0.980 / 0.003 / 0.009 / 0.009 | 0.902 / 0.080 / 0.012 / 0.005 |
| 60-100 ms | 17603 | 0.984 / 0.003 / 0.007 / 0.006 | 0.985 / 0.003 / 0.006 / 0.006 | 0.920 / 0.061 / 0.013 / 0.006 |
| 100-200 ms | 38293 | 0.984 / 0.003 / 0.008 / 0.005 | 0.985 / 0.003 / 0.007 / 0.005 | 0.909 / 0.070 / 0.014 / 0.007 |
| >= 200 ms | 132566 | 0.985 / 0.002 / 0.006 / 0.006 | 0.985 / 0.002 / 0.006 / 0.007 | 0.913 / 0.070 / 0.012 / 0.005 |

Per livello del frame rispetto al 95° percentile dei frame voiced del file (solo ZVIA lag 0):

| intervallo | frame (rif. voiced) | ZVIA lag 0 corretti / mancati / ottava / altro |
|---|---|---|
| < -40 dB | 32 | 0.125 / 0.781 / 0.000 / 0.094 |
| -40..-30 | 448 | 0.739 / 0.181 / 0.036 / 0.045 |
| -30..-20 | 3897 | 0.892 / 0.043 / 0.004 / 0.061 |
| -20..-10 | 33607 | 0.966 / 0.003 / 0.008 / 0.022 |
| >= -10 dB | 178260 | 0.984 / 0.003 / 0.007 / 0.006 |

Distribuzione della periodicità (1 - CMNDF minima, 10 classi da 0 a 1) di ZVIA lag 0: frame voiced mancati `0.05 0.03 0.07 0.11 0.30 0.19 0.02 0.06 0.10 0.07`; frame voiced rilevati `0.00 0.00 0.00 0.00 0.00 0.00 0.01 0.02 0.05 0.92`; falsi allarmi `0.00 0.00 0.00 0.00 0.00 0.15 0.19 0.18 0.21 0.27`; unvoiced rifiutati `0.12 0.10 0.21 0.26 0.18 0.07 0.02 0.02 0.01 0.01`.

File peggiori per ZVIA lag 0:

| file | gruppo | ZVIA lag 0 RPA / VR / VFA / ottava | YIN rif. RPA |
|---|---|---|---|
| `vocadito\extracted\Audio\vocadito_34.wav` | singer=S27, avg_midi=58.0 | 0.895 / 0.994 / 0.599 / 0.093 | 0.627 |
| `vocadito\extracted\Audio\vocadito_21.wav` | singer=S16, avg_midi=50.0 | 0.909 / 0.997 / 0.476 / 0.000 | 0.780 |
| `vocadito\extracted\Audio\vocadito_30.wav` | singer=S24, avg_midi=56.0 | 0.961 / 0.993 / 0.370 / 0.013 | 0.778 |
| `vocadito\extracted\Audio\vocadito_22.wav` | singer=S17, avg_midi=59.0 | 0.964 / 0.994 / 0.179 / 0.004 | 0.913 |
| `vocadito\extracted\Audio\vocadito_9.wav` | singer=S6, avg_midi=62.0 | 0.968 / 0.990 / 0.190 / 0.005 | 0.915 |
| `vocadito\extracted\Audio\vocadito_2.wav` | singer=S2, avg_midi=65.0 | 0.969 / 0.996 / 0.150 / 0.026 | 0.864 |

Esempi concreti (segmenti di errore più lunghi, >= 20 ms consecutivi):

| file | intervallo (s) | tipo | rif. (Hz) | ZVIA (Hz) | YIN rif. (Hz) | livello rel. (dB) | periodicita | dall'attacco (s) |
|---|---|---|---|---|---|---|---|---|
| `vocadito\extracted\Audio\vocadito_2.wav` | 21.574-22.009 | errore d'ottava | 413.6 | 827.8 | 827.8 | -0.1 | 1.00 | 3.166 |
| `vocadito\extracted\Audio\vocadito_33.wav` | 8.520-8.665 | errore d'ottava | 230.2 | 114.4 | 112.0 | -7.4 | 0.94 | 0.075 |
| `vocadito\extracted\Audio\vocadito_34.wav` | 2.120-2.260 | errore d'ottava | 195.6 | 98.0 | 0.0 | -8.3 | 0.89 | 0.076 |
| `vocadito\extracted\Audio\vocadito_2.wav` | 27.740-27.863 | errore d'ottava | 398.8 | 799.6 | 797.9 | -0.5 | 1.00 | 1.671 |
| `vocadito\extracted\Audio\vocadito_2.wav` | 34.269-34.331 | mancato (unvoiced) | 258.1 | 259.0 | 125.9 | -30.1 | 0.89 | 4.164 |
| `vocadito\extracted\Audio\vocadito_3.wav` | 17.825-17.852 | mancato (unvoiced) | 174.8 | 175.2 | 0.0 | -31.4 | 0.84 | 0.177 |
| `vocadito\extracted\Audio\vocadito_3.wav` | 5.707-5.734 | mancato (unvoiced) | 118.6 | 772.7 | 0.0 | -12.2 | 0.40 | 0.014 |
| `vocadito\extracted\Audio\vocadito_17.wav` | 7.697-7.722 | mancato (unvoiced) | 233.3 | 237.3 | 236.6 | -46.7 | 0.92 | 6.505 |
| `vocadito\extracted\Audio\vocadito_21.wav` | 11.153-11.662 | altro errore | 159.1 | 477.2 | 470.8 | -3.2 | 1.00 | 0.422 |
| `vocadito\extracted\Audio\vocadito_21.wav` | 16.850-17.264 | altro errore | 162.5 | 486.7 | 163.9 | -4.0 | 1.00 | 0.335 |
| `vocadito\extracted\Audio\vocadito_21.wav` | 17.596-17.942 | altro errore | 162.1 | 486.6 | 241.6 | -4.0 | 1.00 | 0.281 |
| `vocadito\extracted\Audio\vocadito_21.wav` | 17.282-17.411 | altro errore | 160.6 | 480.9 | 241.6 | -3.5 | 1.00 | 0.625 |
| `vocadito\extracted\Audio\vocadito_29.wav` | 3.481-3.920 | falso allarme | 0.0 | 100.9 | 0.0 | -26.0 | 0.83 | - |
| `vocadito\extracted\Audio\vocadito_15.wav` | 4.926-5.262 | falso allarme | 0.0 | 240.6 | 240.7 | -27.3 | 0.99 | - |
| `vocadito\extracted\Audio\vocadito_15.wav` | 9.767-10.073 | falso allarme | 0.0 | 311.7 | 310.3 | -31.6 | 0.99 | - |
| `vocadito\extracted\Audio\vocadito_36.wav` | 22.997-23.227 | falso allarme | 0.0 | 105.9 | 0.0 | -11.1 | 0.89 | - |

Spettro dei segmenti d'errore di pitch più lunghi (chi ha ragione, il riferimento o il tracker?):

| file | intervallo (s) | rif. (Hz) | ZVIA (Hz) | livello a 0.5 / 1 / 1.5 / 2 / 3 x rif. (dB rispetto alla parziale più forte) |
|---|---|---|---|---|
| `vocadito\extracted\Audio\vocadito_21.wav` | 11.153-11.662 | 159.1 | 477.2 | -66.3 / -15.7 / -57.4 / -11.3 / 0.0 |
| `vocadito\extracted\Audio\vocadito_2.wav` | 21.574-22.009 | 413.6 | 827.8 | -62.3 / -21.0 / -56.2 / 0.0 / -21.9 |
| `vocadito\extracted\Audio\vocadito_21.wav` | 16.850-17.264 | 162.5 | 486.7 | -68.7 / -15.9 / -66.8 / -12.9 / 0.0 |
| `vocadito\extracted\Audio\vocadito_21.wav` | 17.596-17.942 | 162.1 | 486.6 | -59.3 / -14.0 / -55.6 / -12.0 / -1.2 |
| `vocadito\extracted\Audio\vocadito_33.wav` | 8.520-8.665 | 230.2 | 114.4 | -18.8 / -0.0 / -15.7 / -8.3 / -24.1 |
| `vocadito\extracted\Audio\vocadito_34.wav` | 2.120-2.260 | 195.6 | 98.0 | -9.4 / 0.0 / -26.0 / -7.3 / -26.7 |

### PTDB-TUG (parlato, microfono)

Destino dei frame voiced del riferimento (frazioni) e falsi allarmi:

| sistema | corretti (<=50 c) | mancati (dichiarati unvoiced) | errore d'ottava | altro errore >50 c | falsi allarmi (su frame unvoiced) |
|---|---|---|---|---|---|
| ZVIA lag 0 | 0.798 | 0.092 | 0.017 | 0.093 | 0.057 |
| ZVIA lag 4 | 0.798 | 0.092 | 0.016 | 0.093 | 0.057 |
| ZVIA lag 16 | 0.798 | 0.092 | 0.016 | 0.093 | 0.057 |
| YIN (ref.) | 0.600 | 0.374 | 0.009 | 0.018 | 0.012 |
| ACF (ref.) | 0.780 | 0.063 | 0.043 | 0.114 | 0.363 |

Errori d'ottava di ZVIA lag 0: 46741 verso l'alto (armonica), 6519 verso il basso (subarmonica).

Per F0 del riferimento (frazioni corretti / mancati / ottava / altro):

| intervallo | frame (rif. voiced) | ZVIA lag 0 corretti / mancati / ottava / altro | ZVIA lag 4 corretti / mancati / ottava / altro | YIN (ref.) corretti / mancati / ottava / altro |
|---|---|---|---|---|
| < 100 Hz | 652234 | 0.658 / 0.170 / 0.059 / 0.113 | 0.658 / 0.170 / 0.059 / 0.113 | 0.355 / 0.615 / 0.019 / 0.010 |
| 100-150 | 979756 | 0.783 / 0.124 / 0.010 / 0.084 | 0.783 / 0.124 / 0.010 / 0.084 | 0.502 / 0.479 / 0.007 / 0.012 |
| 150-200 | 961494 | 0.857 / 0.047 / 0.001 / 0.095 | 0.857 / 0.047 / 0.001 / 0.095 | 0.740 / 0.236 / 0.001 / 0.023 |
| 200-300 | 628384 | 0.878 / 0.033 / 0.006 / 0.083 | 0.878 / 0.033 / 0.005 / 0.083 | 0.790 / 0.174 / 0.012 / 0.024 |
| 300-450 | 9116 | 0.833 / 0.026 / 0.006 / 0.135 | 0.833 / 0.026 / 0.006 / 0.135 | 0.820 / 0.118 / 0.006 / 0.056 |
| 450-700 | 3 | 0.000 / 1.000 / 0.000 / 0.000 | 0.000 / 1.000 / 0.000 / 0.000 | 0.000 / 1.000 / 0.000 / 0.000 |
| >= 700 | 0 | - | - | - |

Per distanza dall'attacco del segmento voiced del riferimento:

| intervallo | frame (rif. voiced) | ZVIA lag 0 corretti / mancati / ottava / altro | ZVIA lag 4 corretti / mancati / ottava / altro | YIN (ref.) corretti / mancati / ottava / altro |
|---|---|---|---|---|
| 0-30 ms | 480447 | 0.688 / 0.159 / 0.023 / 0.130 | 0.690 / 0.159 / 0.022 / 0.130 | 0.358 / 0.609 / 0.012 / 0.021 |
| 30-60 ms | 469881 | 0.848 / 0.061 / 0.018 / 0.074 | 0.848 / 0.061 / 0.018 / 0.074 | 0.658 / 0.319 / 0.009 / 0.015 |
| 60-100 ms | 538090 | 0.823 / 0.079 / 0.016 / 0.082 | 0.823 / 0.079 / 0.016 / 0.083 | 0.651 / 0.325 / 0.008 / 0.015 |
| 100-200 ms | 859503 | 0.805 / 0.090 / 0.014 / 0.091 | 0.805 / 0.090 / 0.014 / 0.091 | 0.631 / 0.344 / 0.007 / 0.018 |
| >= 200 ms | 885644 | 0.810 / 0.085 / 0.015 / 0.091 | 0.809 / 0.085 / 0.015 / 0.091 | 0.639 / 0.334 / 0.008 / 0.019 |

Per distanza dalla fine del segmento voiced (rilascio):

| intervallo | frame (rif. voiced) | ZVIA lag 0 corretti / mancati / ottava / altro | ZVIA lag 4 corretti / mancati / ottava / altro | YIN (ref.) corretti / mancati / ottava / altro |
|---|---|---|---|---|
| 0-30 ms | 483968 | 0.515 / 0.222 / 0.020 / 0.242 | 0.514 / 0.222 / 0.021 / 0.242 | 0.290 / 0.667 / 0.008 / 0.035 |
| 30-60 ms | 469862 | 0.860 / 0.050 / 0.018 / 0.073 | 0.860 / 0.050 / 0.018 / 0.073 | 0.658 / 0.318 / 0.009 / 0.015 |
| 60-100 ms | 538043 | 0.853 / 0.068 / 0.017 / 0.062 | 0.853 / 0.068 / 0.017 / 0.062 | 0.662 / 0.315 / 0.009 / 0.014 |
| 100-200 ms | 859431 | 0.838 / 0.079 / 0.016 / 0.067 | 0.838 / 0.079 / 0.016 / 0.067 | 0.642 / 0.335 / 0.009 / 0.015 |
| >= 200 ms | 882720 | 0.849 / 0.072 / 0.014 / 0.065 | 0.849 / 0.072 / 0.013 / 0.065 | 0.660 / 0.317 / 0.008 / 0.015 |

Per livello del frame rispetto al 95° percentile dei frame voiced del file (solo ZVIA lag 0):

| intervallo | frame (rif. voiced) | ZVIA lag 0 corretti / mancati / ottava / altro |
|---|---|---|
| < -40 dB | 48457 | 0.006 / 0.968 / 0.001 / 0.025 |
| -40..-30 | 25320 | 0.206 / 0.372 / 0.014 / 0.409 |
| -30..-20 | 146021 | 0.435 / 0.241 / 0.020 / 0.303 |
| -20..-10 | 790481 | 0.693 / 0.132 / 0.025 / 0.150 |
| >= -10 dB | 2217149 | 0.884 / 0.046 / 0.014 / 0.057 |

Distribuzione della periodicità (1 - CMNDF minima, 10 classi da 0 a 1) di ZVIA lag 0: frame voiced mancati `0.11 0.11 0.17 0.23 0.29 0.10 0.00 0.00 0.00 0.00`; frame voiced rilevati `0.00 0.00 0.00 0.00 0.00 0.03 0.05 0.08 0.15 0.69`; falsi allarmi `0.00 0.00 0.00 0.00 0.00 0.19 0.23 0.19 0.17 0.22`; unvoiced rifiutati `0.27 0.18 0.22 0.19 0.11 0.03 0.01 0.00 0.00 0.00`.

File peggiori per ZVIA lag 0:

| file | gruppo | ZVIA lag 0 RPA / VR / VFA / ottava | YIN rif. RPA |
|---|---|---|---|
| `PTDB-TUG\extracted\SPEECH DATA\FEMALE\MIC\F08\mic_F08_si1818.wav` | gender=female, speaker=F08 | 0.000 / 0.171 / 0.265 / 0.662 | 0.001 |
| `PTDB-TUG\extracted\SPEECH DATA\FEMALE\MIC\F08\mic_F08_si1851.wav` | gender=female, speaker=F08 | 0.000 / 0.410 / 0.095 / 0.425 | 0.000 |
| `PTDB-TUG\extracted\SPEECH DATA\FEMALE\MIC\F08\mic_F08_si1863.wav` | gender=female, speaker=F08 | 0.000 / 0.285 / 0.140 / 0.961 | 0.000 |
| `PTDB-TUG\extracted\SPEECH DATA\FEMALE\MIC\F08\mic_F08_si1801.wav` | gender=female, speaker=F08 | 0.059 / 0.473 / 0.071 / 0.537 | 0.057 |
| `PTDB-TUG\extracted\SPEECH DATA\MALE\MIC\M07\mic_M07_si1621.wav` | gender=male, speaker=M07 | 0.084 / 0.154 / 0.135 / 0.139 | 0.043 |
| `PTDB-TUG\extracted\SPEECH DATA\FEMALE\MIC\F08\mic_F08_si1855.wav` | gender=female, speaker=F08 | 0.122 / 0.537 / 0.015 / 0.451 | 0.112 |

Esempi concreti (segmenti di errore più lunghi, >= 20 ms consecutivi):

| file | intervallo (s) | tipo | rif. (Hz) | ZVIA (Hz) | YIN rif. (Hz) | livello rel. (dB) | periodicita | dall'attacco (s) |
|---|---|---|---|---|---|---|---|---|
| `PTDB-TUG\extracted\SPEECH DATA\FEMALE\MIC\F08\mic_F08_si1820.wav` | 5.835-6.260 | errore d'ottava | 99.5 | 196.1 | 194.3 | -7.1 | 0.99 | 0.219 |
| `PTDB-TUG\extracted\SPEECH DATA\FEMALE\MIC\F06\mic_F06_sx230.wav` | 5.295-5.653 | errore d'ottava | 90.3 | 180.8 | 0.0 | -12.2 | 0.72 | 0.217 |
| `PTDB-TUG\extracted\SPEECH DATA\FEMALE\MIC\F06\mic_F06_si1552.wav` | 4.765-5.118 | errore d'ottava | 89.7 | 180.3 | 0.0 | -8.4 | 0.76 | 0.184 |
| `PTDB-TUG\extracted\SPEECH DATA\FEMALE\MIC\F06\mic_F06_si1549.wav` | 3.357-3.705 | errore d'ottava | 97.7 | 197.5 | 191.0 | -6.9 | 0.99 | 0.204 |
| `PTDB-TUG\extracted\SPEECH DATA\MALE\MIC\M07\mic_M07_si1621.wav` | 0.219-2.756 | mancato (unvoiced) | 100.0 | 170.0 | 0.0 | -52.3 | 0.18 | 1.270 |
| `PTDB-TUG\extracted\SPEECH DATA\FEMALE\MIC\F08\mic_F08_si1818.wav` | 1.018-2.316 | mancato (unvoiced) | 100.0 | 307.9 | 0.0 | -47.0 | 0.11 | 0.652 |
| `PTDB-TUG\extracted\SPEECH DATA\FEMALE\MIC\F08\mic_F08_si1818.wav` | 5.689-6.875 | mancato (unvoiced) | 100.0 | 319.5 | 0.0 | -46.4 | 0.11 | 0.593 |
| `PTDB-TUG\extracted\SPEECH DATA\FEMALE\MIC\F08\mic_F08_si1800.wav` | 5.289-6.246 | mancato (unvoiced) | 100.2 | 242.0 | 0.0 | -49.7 | 0.15 | 0.477 |
| `PTDB-TUG\extracted\SPEECH DATA\FEMALE\MIC\F08\mic_F08_si1851.wav` | 2.720-3.044 | altro errore | 100.1 | 259.8 | 255.1 | -1.4 | 1.00 | 0.394 |
| `PTDB-TUG\extracted\SPEECH DATA\FEMALE\MIC\F08\mic_F08_si1827.wav` | 2.687-2.997 | altro errore | 98.8 | 265.3 | 265.2 | -3.1 | 0.99 | 0.364 |
| `PTDB-TUG\extracted\SPEECH DATA\FEMALE\MIC\F06\mic_F06_si1432.wav` | 6.075-6.305 | altro errore | 59.0 | 176.5 | 0.0 | -13.3 | 0.87 | 0.232 |
| `PTDB-TUG\extracted\SPEECH DATA\FEMALE\MIC\F08\mic_F08_si1808.wav` | 2.827-3.019 | altro errore | 99.1 | 275.0 | 274.2 | -2.5 | 0.97 | 0.205 |
| `PTDB-TUG\extracted\SPEECH DATA\FEMALE\MIC\F04\mic_F04_si1027.wav` | 3.080-3.605 | falso allarme | 0.0 | 228.4 | 206.3 | -10.5 | 0.97 | - |
| `PTDB-TUG\extracted\SPEECH DATA\FEMALE\MIC\F01\mic_F01_si616.wav` | 5.948-6.408 | falso allarme | 0.0 | 191.4 | 190.9 | -3.2 | 0.98 | - |
| `PTDB-TUG\extracted\SPEECH DATA\FEMALE\MIC\F01\mic_F01_si575.wav` | 4.370-4.815 | falso allarme | 0.0 | 178.4 | 177.3 | -7.2 | 0.97 | - |
| `PTDB-TUG\extracted\SPEECH DATA\FEMALE\MIC\F04\mic_F04_sx171.wav` | 6.777-7.206 | falso allarme | 0.0 | 179.5 | 179.5 | -5.7 | 0.99 | - |

Spettro dei segmenti d'errore di pitch più lunghi (chi ha ragione, il riferimento o il tracker?):

| file | intervallo (s) | rif. (Hz) | ZVIA (Hz) | livello a 0.5 / 1 / 1.5 / 2 / 3 x rif. (dB rispetto alla parziale più forte) |
|---|---|---|---|---|
| `PTDB-TUG\extracted\SPEECH DATA\FEMALE\MIC\F08\mic_F08_si1820.wav` | 5.835-6.260 | 99.5 | 196.1 | -50.0 / -53.6 / -47.1 / 0.0 / -35.3 |
| `PTDB-TUG\extracted\SPEECH DATA\FEMALE\MIC\F06\mic_F06_sx230.wav` | 5.295-5.653 | 90.3 | 180.8 | -50.6 / -19.1 / -31.8 / 0.0 / -15.7 |
| `PTDB-TUG\extracted\SPEECH DATA\FEMALE\MIC\F06\mic_F06_si1552.wav` | 4.765-5.118 | 89.7 | 180.3 | -52.9 / -22.6 / -52.8 / 0.0 / -10.7 |
| `PTDB-TUG\extracted\SPEECH DATA\FEMALE\MIC\F06\mic_F06_si1549.wav` | 3.357-3.705 | 97.7 | 197.5 | -48.9 / -30.0 / -39.7 / -1.6 / -17.7 |
| `PTDB-TUG\extracted\SPEECH DATA\FEMALE\MIC\F08\mic_F08_si1851.wav` | 2.720-3.044 | 100.1 | 259.8 | -50.9 / -53.1 / -52.2 / -38.6 / -6.8 |
| `PTDB-TUG\extracted\SPEECH DATA\FEMALE\MIC\F08\mic_F08_si1826.wav` | 3.780-4.095 | 99.7 | 192.3 | -53.0 / -58.9 / -48.1 / -2.1 / -41.4 |

## 5. VocalSet: statistiche senza riferimento

**Nessuna annotazione F0**: queste cifre descrivono il comportamento (voicing, salti d'ottava tra frame consecutivi, confidenza, accordo con YIN), non l'accuratezza.

| technique | file | s voiced (ZVIA 0) | frazione voiced ZVIA 0 / ZVIA 4 / YIN | salti d'ottava al s ZVIA 0 / ZVIA 4 / YIN | salti >300 c (non d'ottava) al s ZVIA 0 / YIN | confidenza mediana ZVIA 0 | accordo ZVIA-YIN entro 50 c | ZVIA-YIN a un'ottava |
|---|---|---|---|---|---|---|---|---|
| belt | 41 | 280 | 0.909 / 0.909 / 0.843 | 0.04 / 0.04 / 0.44 | 0.38 / 0.07 | 0.94 | 0.991 | 0.006 |
| breathy | 40 | 302 | 0.905 / 0.905 / 0.884 | 0.09 / 0.07 / 0.34 | 0.09 / 0.04 | 0.95 | 0.994 | 0.004 |
| fast_forte | 77 | 213 | 0.848 / 0.848 / 0.717 | 0.31 / 0.30 / 0.93 | 0.55 / 0.13 | 0.94 | 0.972 | 0.017 |
| fast_piano | 75 | 211 | 0.855 / 0.855 / 0.789 | 0.14 / 0.12 / 0.51 | 0.13 / 0.02 | 0.94 | 0.985 | 0.006 |
| forte | 20 | 166 | 0.833 / 0.833 / 0.782 | 0.43 / 0.43 / 2.18 | 0.14 / 0.05 | 0.94 | 0.952 | 0.046 |
| inhaled | 20 | 79 | 0.661 / 0.661 / 0.550 | 1.87 / 1.74 / 3.03 | 1.37 / 0.70 | 0.94 | 0.973 | 0.016 |
| lip_trill | 40 | 245 | 0.860 / 0.860 / 0.282 | 0.14 / 0.08 / 0.92 | 0.20 / 0.20 | 0.91 | 0.845 | 0.003 |
| messa | 20 | 222 | 0.788 / 0.788 / 0.766 | 0.19 / 0.18 / 0.74 | 0.21 / 0.29 | 0.94 | 0.977 | 0.016 |
| pp | 20 | 164 | 0.846 / 0.846 / 0.828 | 0.04 / 0.03 / 0.44 | 0.32 / 0.20 | 0.95 | 0.993 | 0.002 |
| slow_forte | 79 | 693 | 0.904 / 0.904 / 0.842 | 0.21 / 0.20 / 0.92 | 0.49 / 0.15 | 0.94 | 0.975 | 0.016 |
| slow_piano | 79 | 722 | 0.910 / 0.910 / 0.890 | 0.10 / 0.10 / 0.43 | 0.18 / 0.07 | 0.95 | 0.989 | 0.006 |
| spoken | 20 | 188 | 0.776 / 0.776 / 0.673 | 0.45 / 0.38 / 0.68 | 0.51 / 0.11 | 0.94 | 0.989 | 0.005 |
| straight | 120 | 1733 | 0.862 / 0.862 / 0.829 | 0.07 / 0.06 / 0.40 | 0.17 / 0.04 | 0.94 | 0.984 | 0.009 |
| trill | 19 | 178 | 0.825 / 0.825 / 0.766 | 0.21 / 0.21 / 1.76 | 0.30 / 0.03 | 0.94 | 0.960 | 0.027 |
| trillo | 20 | 138 | 0.761 / 0.761 / 0.664 | 0.24 / 0.20 / 1.24 | 0.39 / 0.09 | 0.94 | 0.969 | 0.020 |
| vibrado | 1 | 7 | 0.923 / 0.923 / 0.918 | 0.00 / 0.00 / 1.20 | 0.00 / 0.30 | 0.94 | 0.983 | 0.013 |
| vibrato | 97 | 1597 | 0.882 / 0.882 / 0.780 | 0.14 / 0.13 / 0.43 | 0.45 / 0.13 | 0.94 | 0.982 | 0.004 |
| vocal_fry | 39 | 318 | 0.877 / 0.877 / 0.612 | 2.87 / 2.37 / 2.50 | 8.21 / 0.69 | 0.92 | 0.952 | 0.021 |

| voice | file | s voiced (ZVIA 0) | frazione voiced ZVIA 0 / ZVIA 4 / YIN | salti d'ottava al s ZVIA 0 / ZVIA 4 / YIN | salti >300 c (non d'ottava) al s ZVIA 0 / YIN | confidenza mediana ZVIA 0 | accordo ZVIA-YIN entro 50 c | ZVIA-YIN a un'ottava |
|---|---|---|---|---|---|---|---|---|
| baritone | 121 | 1226 | 0.860 / 0.860 / 0.751 | 0.20 / 0.18 / 0.68 | 0.77 / 0.15 | 0.94 | 0.977 | 0.009 |
| bass | 41 | 331 | 0.887 / 0.887 / 0.782 | 0.19 / 0.17 / 0.69 | 0.37 / 0.02 | 0.94 | 0.992 | 0.005 |
| bass(?) | 42 | 360 | 0.889 / 0.889 / 0.721 | 0.27 / 0.22 / 1.34 | 0.90 / 0.04 | 0.94 | 0.973 | 0.022 |
| bass-baritone | 42 | 337 | 0.891 / 0.891 / 0.639 | 0.39 / 0.34 / 1.49 | 1.77 / 0.38 | 0.93 | 0.967 | 0.016 |
| countertenor | 42 | 406 | 0.910 / 0.910 / 0.883 | 0.20 / 0.19 / 1.01 | 0.98 / 0.53 | 0.94 | 0.960 | 0.018 |
| mezzo-soprano | 84 | 808 | 0.828 / 0.828 / 0.782 | 0.32 / 0.28 / 0.51 | 0.32 / 0.07 | 0.94 | 0.979 | 0.007 |
| soprano | 289 | 2443 | 0.853 / 0.853 / 0.804 | 0.27 / 0.23 / 0.42 | 0.60 / 0.07 | 0.94 | 0.983 | 0.006 |
| tenor | 124 | 1147 | 0.882 / 0.882 / 0.774 | 0.22 / 0.19 / 0.61 | 0.57 / 0.08 | 0.94 | 0.987 | 0.008 |
| tenor(?) | 42 | 394 | 0.902 / 0.902 / 0.795 | 0.72 / 0.64 / 1.65 | 0.27 / 0.06 | 0.94 | 0.961 | 0.033 |

| context | file | s voiced (ZVIA 0) | frazione voiced ZVIA 0 / ZVIA 4 / YIN | salti d'ottava al s ZVIA 0 / ZVIA 4 / YIN | salti >300 c (non d'ottava) al s ZVIA 0 / YIN | confidenza mediana ZVIA 0 | accordo ZVIA-YIN entro 50 c | ZVIA-YIN a un'ottava |
|---|---|---|---|---|---|---|---|---|
| arpeggios | 275 | 1549 | 0.889 / 0.889 / 0.753 | 0.41 / 0.35 / 0.61 | 1.17 / 0.12 | 0.94 | 0.979 | 0.006 |
| excerpts | 138 | 2671 | 0.858 / 0.858 / 0.787 | 0.11 / 0.09 / 0.33 | 0.30 / 0.08 | 0.94 | 0.985 | 0.003 |
| long_tones | 139 | 1107 | 0.798 / 0.798 / 0.750 | 0.33 / 0.31 / 1.33 | 0.34 / 0.17 | 0.94 | 0.967 | 0.026 |
| scales | 275 | 2128 | 0.900 / 0.900 / 0.807 | 0.37 / 0.32 / 0.86 | 0.87 / 0.15 | 0.94 | 0.978 | 0.012 |

File con più salti d'ottava (ZVIA lag 0):

| file | tecnica / voce | salti d'ottava al s (ZVIA 0) | primi istanti (s) | YIN salti al s |
|---|---|---|---|---|
| `VocalSet\extracted\FULL\female7\long_tones\inhaled\f7_long_inhaled_a.wav` | inhaled / soprano | 14.24 | 0.348, 0.371, 2.084 | 15.72 |
| `VocalSet\extracted\FULL\female5\arpeggios\vocal_fry\f5_arpeggios_vocal_fry_a.wav` | vocal_fry / mezzo-soprano | 9.44 | 0.930, 1.759, 1.760 | 8.95 |
| `VocalSet\extracted\FULL\female4\arpeggios\vocal_fry\f4_arpeggios_vocal_fry_a.wav` | vocal_fry / soprano | 8.77 | 0.650, 0.839, 0.929 | 10.23 |
| `VocalSet\extracted\FULL\female2\long_tones\inhaled\f2_long_inhaled_a.wav` | inhaled / soprano | 7.71 | 0.719, 0.728, 1.116 | 23.29 |
| `VocalSet\extracted\FULL\female8\arpeggios\vocal_fry\f8_arpeggios_vocal_fry_a.wav` | vocal_fry / mezzo-soprano | 7.51 | 0.406, 1.027, 1.165 | 8.60 |
| `VocalSet\extracted\FULL\female4\scales\vocal_fry\f4_scales_vocal_fry_a.wav` | vocal_fry / soprano | 6.91 | 0.660, 0.761, 0.877 | 5.69 |

## 6. Analisi dei guasti e proposte DSP

Sintesi dalle tabelle della sezione 4 (misure eseguite prima dei controlli di robustezza del commit
`f987cf8`; un rerun completo dei soli ZVIA è stato avviato ma non concluso in questa sessione).

1. **Falsi allarmi di voicing sul canto (vocadito, 25 % dei frame non voiced del riferimento).** ZVIA dichiara
   voiced parti che l'annotazione considera non intonate: code di note, respiri intonati, attacchi. Per la
   correzione l'effetto è limitato (la confidenza è bassa e il gate riduce la correzione; i frame poco
   periodici vanno al motore spettrale in modalità Auto), ma per l'analisi pura serve una soglia di voicing
   dipendente dal livello relativo alla nota in corso. *Proposta*: isteresi di voicing legata al livello della
   nota (−18 dB dal picco della nota → unvoiced) e calibrazione della soglia su vocadito.
2. **Errori d'ottava residui sul canto (0.7 %, prevalentemente verso il basso, 150–200 Hz).** Tipico di
   vocali con H1 debole. *Proposta*: penalità di emissione sul candidato subarmonico quando il controllo
   inter-armonico (`IHR`) del candidato più acuto è basso; verificare l'effetto dei controlli di `f987cf8`.
3. **Parlato (PTDB-TUG): mancati 9 %, "altro errore" 9 %, ottava 1.7 % (verso l'alto).** Il parlato ha F0
   molto mobile e attacchi creaky; il riferimento da laringografo segue anche cicli irregolari che ZVIA
   scarta. *Proposta*: per il profilo Rap/Spoken, finestra d'analisi più corta e costo di transizione più
   basso; la classificazione di fonazione (fry → non corretto) è già il comportamento voluto per la correzione.
4. **Allineamento temporale.** Gli offset ottimi del riferimento (+5 ms vocadito, +22.5 ms PTDB-TUG) dipendono
   dalle convenzioni delle annotazioni: le metriche sono riportate con l'offset migliore per ogni dataset.

Nessuna di queste misure riguarda la qualità audio della correzione (vedi `QUALITY_BENCHMARK.md`).

