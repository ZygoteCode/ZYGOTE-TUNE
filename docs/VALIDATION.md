# ZYGOTE TUNE — Protocollo di validazione e risultati

Regola: nessuna affermazione di superiorità senza misura. Tutti i numeri qui riportati sono
generati dagli script di `Research/Python` e dai test Catch2; i report completi sono in
`Research/Reports/` (rigenerabili con un comando).

## 1. Test automatici (Catch2, `Tests/`)
31 casi / 164 asserzioni al momento della release 0.1.0, tra cui: stima del pitch su toni puri,
vocali con armoniche formantiche dominanti (98–523 Hz), fondamentale debole o mancante, vibrato,
glissando, rumore, SNR 10 dB, tutte le frequenze di campionamento 44.1–192 kHz; PSOLA (identità,
accuratezza degli shift, livello, formanti); motore Live (latenza, trasparenza, accuratezza);
ZAPTE (tempo di retune, vibrato indipendente dalla velocità, flex, scale, anticipazione, MIDI,
consonanti, Auto Key); catena completa nelle modalità Live/Standard/High; latenza per modalità;
invarianza alla dimensione dei blocchi; **zero allocazioni** nei percorsi audio.

## 2. Materiale di prova
Suite sintetica con verità esatta (`zt/signals.py`): sorgente armonica con inclinazione spettrale,
inviluppo formantico valutato su ogni armonica (vocali a, e, i, o, u), jitter/shimmer, rumore di
respiro, rumore additivo, distorsione, glissando, melisma, vibrato, frasi con pause. **Limite**: non
sostituisce registrazioni reali annotate; i dataset con licenza compatibile individuati dalla
ricerca (VocalSet, vocadito — CC BY 4.0; PTDB-TUG — ODbL) richiedono un download da approvare.

## 3. Metriche
Stile mir_eval: RPA (frazione di frame vocalizzati di riferimento entro 50 cent), RCA (chroma),
GPE (errore > 20 %), tasso di errori d'ottava (|errore| ≈ 1200/2400 ± 150 cent), errore mediano e
RMSE fine (≤ 50 cent), VDE (errore di decisione voiced/unvoiced), ECE (calibrazione della
confidenza, 5 classi). Esclusi i frame entro 30 ms dai bordi di voicing e i primi/ultimi 50 ms.

## 4. Stima del pitch — sintesi (`PITCH_BENCHMARK.md`)
- ZVIA (consenso) ha RPA 1.000 su 21 dei 22 segnali e **nessun errore d'ottava** sull'intera suite;
  melisma con note da 90 ms: 0.871 (YIN di riferimento 0.877: limite comune delle finestre).
- SNR 0 dB: ZVIA 0.979 (causale), 0.988 (ritardo di decodifica 4 frame) contro 0.361 (solo regola
  YIN), 0.771 (solo NCCF), 0.941 (solo evidenza spettrale): il consenso supera ogni stimatore
  singolo sugli stessi frame.
- Voce con respiro e SNR 5 dB: il YIN di riferimento (soglia 0.1) dichiara tutto non vocalizzato;
  ZVIA 1.000.
- Vocal fry 62 Hz con jitter 3 %: ZVIA 1.000, YIN di riferimento 0.895.
- Il ritardo di decodifica (lookahead) migliora soprattutto i casi rumorosi; sugli altri non cambia
  nulla — misurato, non presunto.

## 5. Correzione — sintesi (`CORRECTION_BENCHMARK.md`)
- Nota tenuta stonata di +35 cent: deviazione residua mediana 0.86–0.88 cent (PSOLA), 1.26 cent
  (Live); 95° percentile 2.5–3.4 cent.
- Retune Speed: 10/50/200 ms producono un assestamento al 90 % misurato di 7.5/47.5/197.5 ms
  (risoluzione 2.5 ms); valori negativi: correzione già completa all'attacco della nota.
- Note Stabilizer su una nota cantata a metà tra due semitoni: 1.33 cambi di target al secondo a
  0 %, nessuno a 50 % e 100 %.
- Vibrato a Retune 0 ms (dove i correttori classici lo appiattiscono): con Vibrato 100 % l'ampiezza
  resta 80.8 cent (ingresso 80), centro corretto entro 0.6 cent; con 0 % il residuo è 9.5 cent.
- Formanti (test armonico esatto): con PSOLA e preserve 100 % l'errore rispetto all'inviluppo
  preservato è 0.8–1.5 dB per ±200/±500 cent; con preserve 0 % e nel motore Live i formanti seguono
  il pitch (errore 0.4 dB rispetto a quel modello), come documentato.
- Trasparenza: con Strength 0 l'uscita è identica all'ingresso allineato (null 238 dB) in tutte le
  modalità.
- CPU (`zygote_tune_perf`, solo `process()`, stereo, un core): 3.8–4.8 % a 44.1/48 kHz e
  4.1–5.6 % a 96 kHz secondo la modalità (fattore 18–27× tempo reale). Il benchmark Python, che
  include avvio del processo e I/O su file, riporta valori più alti (7–12×) e serve solo come limite
  superiore.

## 6. Confronto con prodotti commerciali
Non eseguito: richiede le licenze dei prodotti e lo stesso materiale reale a pari tonalità, target,
loudness e latenza. Il protocollo resta quello della specifica (sez. 16.5); nessuna superiorità è
dichiarata finché non viene eseguito.

## 7. Test d'ascolto
Previsti (ABX/MUSHRA su naturalezza, timbro, vibrato, transizioni, artefatti, intonazione
percepita) e non ancora eseguiti.

## 8. Round 2 — qualità audio, dati reali, robustezza

### 8.1 Test automatici
99 casi DSP (Catch2, `zygote_tune_tests`) e 8 casi del plug-in (`zygote_tune_integration_tests`, 867 asserzioni,
tutti i 199 preset renderizzati senza valori non finiti). Nuove suite: motore spettrale, HNM, ibrido, difetti di
qualità, Studio (modello, piano, timeline, override, round-trip dello stato), calibrazione, fonazione.

### 8.2 Qualità audio (`Research/Reports/QUALITY_BENCHMARK.md`, materiale sintetico)
| Difetto | Prima | Dopo |
|---|---|---|
| Giunzioni Live sotto 180 Hz | inter-armonico −42…−53 dB | −88…−115 dB a 110 Hz |
| Note sopra l'intervallo (1300 Hz, Wide) | subarmonica, −13.4 dB di livello | frame *out of range*, nota intatta |
| Note sotto l'intervallo (55 Hz, Wide) | 25 % voiced a 627–651 Hz | 0 % voiced |
| Offset DC + pitch giù | ronzio −39.6 dBFS, DC 0.0433 | DC 0.0500, artefatto ≤ −67 dB sotto il DC |
| Livello dipendente dallo shift | −2.5…+1.25 dB | entro ±0.04 dB |
| Bicordi (terze) | corretti verso un F0 inesistente | riconosciuti e lasciati intatti |
| DC puro | 97–99 % dei frame voiced | 0 % |

Tutti i motori (Voice, Spectral, HNM) portano una vocale a +35 cent a 220.006–220.009 Hz; livello a ±500 cent
entro 0.02 dB con formanti preservati o al seguito.

### 8.3 Dati reali (`Research/Reports/REAL_PITCH_BENCHMARK.md`)
| Dataset | ZVIA RPA | ZVIA ottave | YIN di riferimento RPA |
|---|---|---|---|
| vocadito (canto, 40 file) | 0.979 (0.989 esclusi i bordi di voicing) | 0.7 % | 0.899 (0.944) |
| PTDB-TUG (parlato, sottoinsieme) | 0.798 (0.813 con intervallo Wide) | 1.8 % | 0.600 |

Errore mediano su vocadito 2.24 cent. Il parlato (riferimento da laringografo, F0 molto mobile) è più difficile
per tutti i metodi. VocalSet non ha riferimento: solo statistiche di coerenza. Le misure sono state eseguite
prima dei controlli di robustezza del round 2; il loro confronto "dopo" è nel report quando disponibile.

### 8.4 CPU (`zygote_tune_perf`, solo `process()`, stereo, un core)
| Qualità | 44.1 kHz | 48 kHz | 96 kHz |
|---|---|---|---|
| Live | 4.5 % | 4.8 % | 5.3 % |
| Standard / High / Ultra, motore Auto (PSOLA + PV in parallelo) | 7.3–7.8 % | 9.4–10.2 % | 11.4–11.5 % |

### 8.5 Non ancora fatto
Test d'ascolto, test in DAW e pluginval, confronto con prodotti commerciali.

### 8.6 v0.2.0
- Stereo (0.5 ms, −3 dB tra i canali, ±500 cent, motore Standard): ILD −2.97…−3.02 dB (max 0.15 dB per nota),
  ITD 0.496–0.505 ms, coerenza ≥ 0.999 (prima: ILD alterato fino a 1.36 dB). Test di regressione in
  `QualityDefectTests` (senza la correzione: 2.58 dB invece di 3.00).
- Formant Contrast: dispersione dell'inviluppo 7.4 → 14.7 dB a +100 %, ≈ 0 a −100 %; Formant Freeze: 0.6 dB
  dall'inviluppo congelato. 103 casi DSP, 8 casi del plug-in, 201 preset renderizzati.

### 8.7 v0.3.0
- Bicordi C4+G4 (quinta) e C4+F4 (quarta): 0 % dei frame voiced (lasciati intatti), come la terza C4+E4.
- Limitatore: con ceiling −6 dB il picco d'uscita è esattamente −6.0 dBFS su una vocale già clippata (−0.25 dBFS
  senza limitatore); sotto il ceiling l'uscita è identica bit per bit. 105 casi DSP, 8 casi del plug-in.
