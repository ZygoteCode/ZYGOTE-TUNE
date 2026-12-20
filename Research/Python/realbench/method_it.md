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
